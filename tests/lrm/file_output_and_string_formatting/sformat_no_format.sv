// $sformat needs a format, unlike $swrite, which can have an output variable alone.
module sformat_no_format;
  string s;
  initial $sformat(s);
endmodule
