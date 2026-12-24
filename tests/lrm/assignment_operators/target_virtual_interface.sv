// 11.4.1, 11.4.2, 25.9: a variable reached through a virtual interface is a target.
interface bus_if;
  logic [7:0] data;
endinterface
module top;
  bus_if u ();
  virtual bus_if v;
  initial begin
    v = u;
    u.data = 8'h0f;
    v.data += 1;
    $display("%h", u.data);
    v.data++;
    $display("%h", u.data);
  end
endmodule
