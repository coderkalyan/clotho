module top;
  wire logic v[4];
  task automatic raise(ref logic r);
    r = 1'b1;
  endtask
  initial begin
    raise(v[1]);
    $display("v[1]=%b", v[1]);
  end
endmodule
