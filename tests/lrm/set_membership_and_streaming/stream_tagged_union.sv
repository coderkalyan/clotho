// 11.4.14.1: only an untagged unpacked union can be streamed; a tagged one is an error.
module top;
  typedef union tagged {
    void Invalid;
    byte Valid;
  } maybe_t;
  maybe_t m;
  byte q [$];
  initial begin
    m = tagged Valid (8'h11);
    q = {>>{m}};
  end
endmodule
