module top;
  class C;
    int p;
  endclass
  C c = new;
  task automatic replace(ref C h);
    C n = new;
    n.p = 2;
    h = n;
    #5;
  endtask
  initial begin
    c.p = 1;
    replace(c);
  end
  initial #2 $display("p=%0d", c.p);
endmodule
