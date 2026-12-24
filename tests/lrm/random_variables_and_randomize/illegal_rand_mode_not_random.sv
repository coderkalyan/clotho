class C;
  rand bit [3:0] x;
  int y;
endclass

module top;
  C p = new;

  initial begin
    p.y.rand_mode(0);
  end
endmodule
