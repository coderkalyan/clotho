module top;
  logic [15:0] v = 16'h1234;
  task produce(output logic [7:0] r);
    r = 8'hab;
  endtask
  initial begin
    produce(v[11:4]);
    $display("%h", v);
  end
endmodule
