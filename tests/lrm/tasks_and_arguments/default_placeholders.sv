module top;
  task read(int j = 0, int k, int data = 1);
    $display("%0d %0d %0d", j, k, data);
  endtask
  initial begin
    read( , 5 );
    read( 2, 5 );
    read( , 5, );
    read( , 5, 7 );
    read( 1, 5, 2 );
  end
endmodule
