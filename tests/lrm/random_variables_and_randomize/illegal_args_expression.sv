class C;
  rand bit [3:0] a [2];
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize(a[1]);
  end
endmodule
