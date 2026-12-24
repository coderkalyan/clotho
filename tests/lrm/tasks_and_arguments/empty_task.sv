module top;
  task nothing;
  endtask
  initial begin
    nothing();
    $display("returned");
  end
endmodule
