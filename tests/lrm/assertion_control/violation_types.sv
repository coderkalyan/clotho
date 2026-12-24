// 20.11, 12.4.2.1, 12.5.3.1: Off with type 32, 64 or 128 disables the violation reports of unique,
// unique0 or priority statements. The statements still execute, and so do assertions.
module top;
  bit x, y, none;

  task check(string what);
    a1: assert (x) $display("%s off: assertion ran", what);
  endtask

  initial begin
    #1 x = 1;
    y = 1;

    $assertcontrol(4, 32);
    check("unique");
    unique if (x) $display("unique if: first");
    else if (y) $display("unique if: second");
    unique case (1'b1)
      x: $display("unique case: first");
      y: $display("unique case: second");
    endcase
    #1 $assertcontrol(3, 32);

    $assertcontrol(4, 64);
    check("unique0");
    unique0 if (x) $display("unique0 if: first");
    else if (y) $display("unique0 if: second");
    #1 $assertcontrol(3, 64);

    $assertcontrol(4, 128);
    check("priority");
    priority if (none) $display("priority if: first");
    #1 $display("done");
  end
endmodule
