// 5.8, 3.14.2.2: the unit that scales a time literal is that of the package or
// module whose text holds it, not of the caller or of the instance it goes to.
package pkg;
  timeunit 1ns;
  timeprecision 1ns;
  function automatic realtime delay_value();
    return 40ns;
  endfunction
endpackage

module child #(parameter real R = 0.0) ();
  timeunit 1ns;
  timeprecision 1ns;
endmodule

module t;
  timeunit 10ns;
  timeprecision 1ns;
  child #(.R(40ns)) c ();
  initial begin
    $display("package function %f", pkg::delay_value());
    $display("override %f", c.R);
  end
endmodule
