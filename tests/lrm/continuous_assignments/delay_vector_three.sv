// On a vector net one delay is chosen for the whole value: falling only for nonzero to
// zero, turn-off for z, rising for everything else, x included.
module top;
  logic [3:0] a;
  wire [3:0] w;
  time t0;
  assign #(7, 3, 5) w = a;

  task change(input logic [3:0] v);
    t0 = $time;
    a = v;
    @(w);
    $display("to %b after %0d", w, $time - t0);
    #20;
  endtask

  initial begin
    a = 4'b0000;
    #50;
    change(4'b1111);
    change(4'b0001);
    change(4'b0000);
    change(4'b0110);
    change(4'bzzzz);
    change(4'b0011);
    change(4'bxxxx);
  end
endmodule
