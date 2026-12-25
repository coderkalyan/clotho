// 25.3, 23.3.3.4: an instance inside an interface is an actual, by name or through a port.
interface channel;
  logic [7:0] v;
endinterface

interface pair;
  channel req();
  channel rsp();
endinterface

module leaf(channel c, input logic [7:0] d);
  initial #1 c.v = d;
endmodule

module mid(pair p);
  leaf l(.c(p.rsp), .d(8'h77));
endmodule

module top;
  pair i();
  leaf a(.c(i.req), .d(8'h66));
  mid b(.p(i));
  initial #2 $display("by name %h, through port %h", i.req.v, i.rsp.v);
endmodule
