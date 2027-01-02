// 10.6, 23.3.3, 25.9: a procedural assignment through a handle, also a delayed nonblocking one,
// leaves the variable of that instance alone while a force or a procedural assign holds it, and
// writes the variables of the other instances.
interface bus(ref logic [7:0] p);
endinterface

module top;
  logic [7:0] a = 1, b = 2, c = 3;
  bus i0(a), i1(b), i2(c);
  virtual bus h[3];

  task automatic write(int k, logic [7:0] x);
    virtual bus v = h[k];
    v.p = x;
    v.p <= #1 x + 8'd1;
  endtask

  initial begin
    h = '{i0, i1, i2};
    force a = 8'h50;
    assign b = 8'h60;
    foreach (h[k]) write(k, 8'(8'h10 + k));
    h[0].p += 8'h01;
    #2 $display("%h %h %h", a, b, c);
    release a;
    deassign b;
    foreach (h[k]) write(k, 8'(8'h20 + k));
    #2 $display("%h %h %h", a, b, c);
  end
endmodule
