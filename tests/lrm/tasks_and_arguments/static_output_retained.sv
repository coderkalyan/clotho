module top;
  integer y;
  task maybe(input bit give, output integer r);
    if (give) r = 7;
  endtask
  initial begin
    y = 0;
    maybe(1'b0, y);
    $display("never assigned %0d", y);
    maybe(1'b1, y);
    $display("assigned %0d", y);
    y = 0;
    maybe(1'b0, y);
    $display("retained %0d", y);
  end
endmodule
