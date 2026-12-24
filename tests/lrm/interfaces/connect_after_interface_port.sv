// 23.2.2.3: a bare port inherits the interface but no dimensions; a typed one is an inout net.
interface bus;
  logic [7:0] x;
  modport mp(input x);
endinterface

module bare(bus.mp a, b);
  logic [15:0] got;
  assign got = {a.x, b.x};
endmodule

module after_array(bus a[2], b);
  logic [23:0] got;
  assign got = {a[0].x, a[1].x, b.x};
endmodule

module typed(bus a, logic b);
  logic seen;
  assign b = (a.x == 8'd1) ? 1'b0 : 1'bz;
  assign seen = b;
endmodule

module top;
  logic drive;
  wire w;
  bus i();
  bus j();
  bus arr[2]();
  bare m1(.a(i), .b(j));
  after_array m2(.a(arr), .b(j));
  typed m3(.a(i), .b(w));
  assign w = drive ? 1'b1 : 1'bz;
  initial begin
    i.x = 8'd1;
    j.x = 8'd2;
    arr[0].x = 8'd3;
    arr[1].x = 8'd4;
    drive = 0;
    #1 $display("bare: %h", m1.got);
    $display("after array: %h", m2.got);
    $display("typed, driven inside: %b", w);
    i.x = 8'd0;
    drive = 1;
    #1 $display("typed, driven outside: %b", m3.seen);
  end
endmodule
