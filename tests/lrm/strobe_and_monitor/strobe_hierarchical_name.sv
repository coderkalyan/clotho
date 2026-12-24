// %m and the arguments of a $strobe belong to the scope and instance that called it, although it
// prints after that scope has finished.
module child #(parameter int ID = 1);
  int v = ID * 10;

  task report;
    $strobe("%m v=%0d", v);
  endtask

  function void note();
    $strobe("%m v=%0d", v);
  endfunction

  initial #(ID) $strobe("%m v=%0d", v);

  initial #(10 + ID) report;

  initial begin : named
    #(20 + ID) fork
      $strobe("%m v=%0d", v);
    join
  end

  initial begin
    #(30 + ID) note();
    v = v + 1;
  end
endmodule

module top;
  child #(.ID(1)) u1 ();
  child #(.ID(2)) u2 ();

  initial #50 $finish;
endmodule
