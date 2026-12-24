module top;
  task read(int j = 0, int k, int data = 1);
    $display("%0d %0d %0d", j, k, data);
  endtask
  initial begin
    read( 1, , 7 );
  end
endmodule
