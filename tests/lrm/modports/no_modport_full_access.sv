// 25.5, 25.7.2: when neither the header nor the connection names a modport,
// everything in the interface is accessible, whatever its modports say.
interface bus;
  logic [7:0] listed, unlisted;
  modport mp (input listed, import get);
  function logic [7:0] get();
    return listed;
  endfunction
  function logic [7:0] other();
    return unlisted;
  endfunction
endinterface

module omni (bus p);
  initial begin
    #1 p.listed = 8'h11;
    p.unlisted = 8'h22;
    #1 $display("signals %h %h", p.listed, p.unlisted);
    $display("functions %h %h", p.get(), p.other());
  end
endmodule

module top;
  bus b();
  omni u(.p(b));
endmodule
