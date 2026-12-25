// %m in a format known only at run time prints the scope of the call, in each instance
// and in a function, and takes no argument.
module runtime_scope_child #(parameter int AT = 1);
  string fmt;

  function void where();
    $display("function %s", $sformatf(fmt, AT));
  endfunction

  initial begin
    fmt = "%m %0d";
    #(AT);
    $display("initial %s", $sformatf(fmt, AT));
    where();
  end
endmodule

module runtime_scope;
  runtime_scope_child #(.AT(1)) a ();
  runtime_scope_child #(.AT(2)) b ();
endmodule
