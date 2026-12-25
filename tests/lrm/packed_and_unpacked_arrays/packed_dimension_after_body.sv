module top;
  struct packed {
    logic [3:0] hi;
    logic [3:0] lo;
  } [1:0] s;
  enum logic [1:0] {A, B} [2:0] e;
  initial begin
    s = 16'hABCD;
    e = 6'b00_01_00;
    $display("%h", s[0].hi);
    $display("%0d %0d %0d", e[2], e[1], e[0]);
  end
endmodule
