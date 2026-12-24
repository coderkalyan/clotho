// 25.5, 23.3.3: a net listed as inout is driven and read by every module
// connected through the modport, and its drivers are resolved.
interface bus;
  wire [7:0] data;
  modport mp (inout data);
endinterface

module agent (bus.mp p);
  logic [7:0] out = 'z;
  wire [7:0] seen;
  assign p.data = out;
  assign seen = p.data;
endmodule

module top;
  bus b();
  agent a(.p(b));
  agent c(.p(b));
  initial begin
    #1 a.out = 8'ha5;
    #1 $display("a drives: %b %b", a.seen, c.seen);
    a.out = 'z;
    c.out = 8'h3c;
    #1 $display("c drives: %b %b", a.seen, c.seen);
    a.out = 8'hf0;
    c.out = 8'hff;
    #1 $display("both drive: %b %b", a.seen, c.seen);
  end
endmodule
