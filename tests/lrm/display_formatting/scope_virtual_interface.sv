// A function called through a virtual interface prints with %m the instance the
// virtual interface refers to at the time of the call.
interface bus_if;
  function void show();
    $display("%m");
  endfunction
endinterface

module top;
  bus_if b0 ();
  bus_if b1 ();
  virtual bus_if v;
  initial begin
    v = b0;
    v.show();
    v = b1;
    v.show();
  end
endmodule
