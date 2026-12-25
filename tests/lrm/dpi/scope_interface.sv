// 35.2.1, 35.7: imports and exports in an interface.
interface bus_if;
  int last;
  import "DPI-C" function void imp_bus(input int a);
  export "DPI-C" function put;
  function void put(int v);
    last = v * 2;
  endfunction
endinterface

module t;
  bus_if b();
  initial begin
    b.put(21);
    $display("last=%0d", b.last);
  end
endmodule
