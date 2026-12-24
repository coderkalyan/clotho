// 6.11.2: x and z also become 0 when only part of a 2-state vector is written.
module top;
  bit [3:0] v;
  bit [1:0] a, c;
  initial begin
    v = 4'b1111;
    v[1] = 1'bx;
    $display("bit-select %b", v);
    v[3:2] = 2'bz1;
    $display("part-select %b", v);
    a = 2'b11;
    c = 2'b11;
    {a, c} = 4'bx1z1;
    $display("concatenation %b %b", a, c);
  end
endmodule
