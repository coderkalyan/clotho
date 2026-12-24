// Ruling on 10.3.3: a value is zero or z only when all of its bits are. So a value with x or
// z bits is nonzero and falls to zero, and a value with only some z bits is no turn-off.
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
    a = 4'b0101;
    #50;
    change(4'b000x);
    change(4'b0000);
    change(4'bz000);
    change(4'bzzzz);
    change(4'b0000);
  end
endmodule
