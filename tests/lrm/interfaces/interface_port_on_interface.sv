// 25.4, 23.3.3.4: an interface may itself have an interface port.
interface bus;
  logic [7:0] v;
endinterface

interface adapter(bus up);
  function void put(input logic [7:0] d);
    up.v = ~d;
  endfunction
endinterface

module m(adapter a);
  initial begin
    #1 a.put(8'h0f);
    $display("%h", top.b.v);
  end
endmodule

module top;
  bus b();
  adapter a(.up(b));
  m u(.a(a));
endmodule
