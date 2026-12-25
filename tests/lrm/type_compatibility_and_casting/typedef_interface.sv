// A type of an interface is reached through a port once a typedef names it locally.
interface intf;
  typedef bit [11:0] data_t;
endinterface
module sub(intf p);
  typedef p.data_t my_data_t;
  my_data_t data;
  initial $display("bits %0d", $bits(data));
endmodule
module top;
  intf i();
  sub s(i);
endmodule
