// 23.6: a select after a path is written in place, with the width the instance has.
module leaf #(parameter int W = 8);
  logic [W-1:0] v = 0;
  struct packed {
    logic [7:0] f;
    logic [7:0] g;
  } s = 0;
  int mem [0:3];
  struct { int x; } r;
endmodule

module top;
  int i = 1;
  leaf a();
  leaf #(100) b();

  initial begin
    a.v[3] = 1;
    b.v[95:80] = 16'hbeef;
    a.s.f <= 8'h5a;
    a.mem[i] <= 7;
    a.r.x = 9;
    i = 2;
    #1;
    $display("bit %h", a.v);
    $display("part %h", b.v);
    $display("packed member %h", a.s);
    $display("element %0d %0d", a.mem[1], a.mem[2]);
    $display("unpacked member %0d", a.r.x);
  end
endmodule
