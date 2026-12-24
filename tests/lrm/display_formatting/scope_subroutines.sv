// In a subroutine %m prints where the subroutine is declared, in the instance
// it was called in, and not the scope of the caller, which may be the parent
// or a sibling, or an expression.
module leaf;
  task show;
    $display("%m");
    begin : part
      $display("%m");
    end
  endtask
  function string who();
    return $sformatf("%m");
  endfunction
endmodule

module peer;
  initial #1 begin
    $display("%s", top.u.who());
    $display("%s", top.w.who());
    top.w.show();
  end
endmodule

module top;
  leaf u ();
  leaf w ();
  peer p ();
  function automatic void report();
    $display("%m");
  endfunction
  initial begin : caller
    report();
    u.show();
  end
endmodule
