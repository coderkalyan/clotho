// A type of an interface port must be renamed by a typedef before a declaration uses it.
interface intf;
  typedef bit [11:0] data_t;
endinterface
module sub(intf p);
  p.data_t data;
endmodule
module top;
  intf i();
  sub s(i);
  initial $display("done");
endmodule
