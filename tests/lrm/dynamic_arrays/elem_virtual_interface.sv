// 7.5, Table 6-7: virtual interface elements start null and are bound one by one.
interface bus_if;
  logic [3:0] data;
endinterface

module test;
  bus_if b0();
  virtual bus_if v[];
  initial begin
    v = new[2];
    $display("%b %b", v[0] == null, v[1] == null);
    v[1] = b0;
    v[1].data = 4'd9;
    $display("%b %0d", v[0] == null, b0.data);
  end
endmodule
