// 6.19.2: the numbers of a range are values, so the generated names have them in plain
// decimal, however the source writes them.
module top;
  enum {A['h9:'hB], B[08:09]} v;
  initial
    for (int i = 0; i < 5; i++) begin
      $display("%s", v.name());
      v = v.next();
    end
endmodule
