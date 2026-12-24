// 23.3.3.4, 25.3.2, 25.7.1: two identical parents each pass their own interface down.
interface bus;
  logic [7:0] v, w;
  assign w = v + 8'd1;
  function automatic logic [7:0] get();
    return v;
  endfunction
endinterface

module src(bus q, input logic [7:0] d);
  logic [7:0] v = 8'hee;
  logic [7:0] back;
  task send(input logic [7:0] x);
    q.v = x;
    back = q.get();
  endtask
  initial begin
    #1 send(d);
    #2 send(d + 8'd5);
  end
endmodule

module dst(bus q);
  logic [7:0] seen;
  always @(q.w) seen = q.w;
endmodule

module pair(bus p, input logic [7:0] d);
  src s(.q(p), .d(d));
  dst t(.q(p));
endmodule

module top;
  bus b0();
  bus b1();
  pair p0(.p(b0), .d(8'd10));
  pair p1(.p(b1), .d(8'd40));
  task show(input string when_);
    $display("%s p0: v=%0d back=%0d seen=%0d", when_, b0.v, p0.s.back, p0.t.seen);
    $display("%s p1: v=%0d back=%0d seen=%0d", when_, b1.v, p1.s.back, p1.t.seen);
  endtask
  initial begin
    #2 show("first");
    #2 show("second");
  end
endmodule
