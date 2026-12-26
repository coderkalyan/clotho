// LRM 10.4.2, 9.4.5: the update of a plain assignment that follows a released one is one event.
interface I;
  logic a = 0;
endinterface

module top;
  I i1();
  virtual I v;
  event e;
  int r = 0, n = 0;
  always @(posedge i1.a) n++;

  initial begin
    v = i1;
    r <= repeat (2) @(posedge i1.a) 1;
    v.a <= @(e) 0;
    #1 -> e;
    v.a <= 1;
    #1 $display("a %b n %0d r %0d", i1.a, n, r);
  end
endmodule
