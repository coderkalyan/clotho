// 25.10: objects and methods are available by hierarchical name without any port.
interface bus;
  logic [7:0] v;
  function void put(input logic [7:0] d);
    v = d;
  endfunction
endinterface

module other;
  initial begin
    #1 top.i.put(8'h47);
    $display("%h", top.i.v);
  end
endmodule

module top;
  bus i();
  other u();
endmodule
