class C;
  rand int x;
  int y;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize() with (x) { x == y; };
  end
endmodule
