// 18.12: an element of a packed array is a part of one variable.
module top;
  bit [1:0][7:0] p;
  int other;
  int ok;
  initial begin
    ok = std::randomize(other, p[1]);
    $display("ok=%0d", ok);
  end
endmodule
