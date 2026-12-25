// 11.4.5: == gives x when only unknown bits leave the relation open, and 0 when
// another element or the indices differ.
module top;
  logic [3:0] a[int], b[int];
  initial begin
    a[1] = 4'bxxxx;
    b[1] = 4'b0000;
    $display("ambiguous %b", a == b);
    a[2] = 1;
    $display("another index %b", a == b);
    b[2] = 2;
    $display("another value %b", a == b);
  end
endmodule
