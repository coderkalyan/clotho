module top;
  integer y;
  task automatic maybe(input bit give, output integer r);
    if (give) r = 7;
  endtask
  initial begin
    maybe(1'b1, y);
    $display("assigned %0d", y);
    maybe(1'b0, y);
    $display("not assigned %0d", y);
  end
endmodule
