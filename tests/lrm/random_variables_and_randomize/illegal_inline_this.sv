class C;
  rand int x;
endclass

module top;
  C p = new;
  int lim = 4;
  int ok;

  initial begin
    ok = p.randomize() with { x == this.lim; };
  end
endmodule
