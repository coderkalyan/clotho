module top;
  class C;
    int p;
  endclass
  C c = new;
  task automatic post(ref static int r, input int v);
    r <= v;
  endtask
  initial begin
    post(c.p, 3);
    #1 $display("p=%0d", c.p);
  end
endmodule
