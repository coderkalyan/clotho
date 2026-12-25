// 7.4.5, Table 7-1: a nonexistent virtual interface element reads null.
interface bus_if;
  logic [3:0] data;
endinterface

module test;
  bus_if b0();
  virtual bus_if v[];
  int i;
  initial begin
    v = new[1];
    v[0] = b0;
    i = 1;
    $display("%b %b", v[0] == null, v[i] == null);
  end
endmodule
