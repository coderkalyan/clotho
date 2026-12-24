module top;
  logic c;
  logic [7:0] s;
  task produce(output logic [8:0] r);
    r = 9'h15a;
  endtask
  initial begin
    produce({c, s});
    $display("c=%b s=%h", c, s);
  end
endmodule
