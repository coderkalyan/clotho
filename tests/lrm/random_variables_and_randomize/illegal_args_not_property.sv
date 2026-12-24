class C;
  rand bit [3:0] x;
endclass

module top;
  C p = new;
  int other;
  int ok;

  initial begin
    ok = p.randomize(other);
  end
endmodule
