// 16.4.1: a matured report can no longer be flushed or cancelled. All four mature in the
// same Observed region; the action of each pair that runs first disables the other.
module top;
  bit go;
  bit seen [1:4];
  task act1();
    seen[1] = 1;
    disable b2;
  endtask
  task act2();
    seen[2] = 1;
    disable b1;
  endtask
  task act3();
    seen[3] = 1;
    disable b4.a4;
  endtask
  task act4();
    seen[4] = 1;
    disable b3.a3;
  endtask
  always @(go) begin : b1
    a1: assert #0 (0) else act1();
  end
  always @(go) begin : b2
    a2: assert #0 (0) else act2();
  end
  always @(go) begin : b3
    a3: assert #0 (0) else act3();
  end
  always @(go) begin : b4
    a4: assert #0 (0) else act4();
  end
  initial begin
    #1 go = 1;
    #1 $display("outermost block disabled: %0d %0d", seen[1], seen[2]);
    $display("assertion disabled: %0d %0d", seen[3], seen[4]);
    $finish;
  end
endmodule
