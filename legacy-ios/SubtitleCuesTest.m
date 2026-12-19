// SPDX-License-Identifier: GPL-3.0-only
#import "SubtitleCues.inc"
#include <assert.h>

int main(void) {
    @autoreleasepool {
        NSString *srt = @"\uFEFF1\r\n00:00:01,000 --> 00:00:03,000\r\n<i>Bonjour &amp; salut</i>\r\n\r\n"
            @"2\r\n00:00:03,000 --> 00:00:04,125\r\nÀ bientôt";
        NSArray *cues = ParseSubtitleCues([srt dataUsingEncoding:NSUTF8StringEncoding]);
        assert(cues.count == 2);
        assert(ActiveSubtitle(cues, 0.9) == nil);
        assert([ActiveSubtitle(cues, 1.0) isEqual:@"Bonjour & salut"]);
        assert([ActiveSubtitle(cues, 3.0) isEqual:@"À bientôt"]);
        assert(ActiveSubtitle(cues, 4.125) == nil);

        NSString *vtt = @"WEBVTT\n\nNOTE internal\nignored\n\n"
            @"00:01.000 --> 00:06.000 align:center\nLe début\n\n"
            @"id\n00:02.500 --> 00:03.250\nAu premier plan\n\n"
            @"00:07.000 --> 00:06.000\nInvalid";
        cues = ParseSubtitleCues([vtt dataUsingEncoding:NSUTF16StringEncoding]);
        assert(cues.count == 2);
        assert([ActiveSubtitle(cues, 2.5) isEqual:@"Au premier plan"]);
        assert([ActiveSubtitle(cues, 3.25) isEqual:@"Le début"]);
        assert(ActiveSubtitle(cues, 6.0) == nil);
        assert(ParseSubtitleCues([@"<html>Not a subtitle</html>" dataUsingEncoding:NSUTF8StringEncoding]).count == 0);
    }
    return 0;
}
