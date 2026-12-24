// The resolution function gets the drivers of both names in one call. The
// second name of the nettype, also_t, is the same net type.
module top;
  typedef logic [7:0] byte_t;
  function automatic byte_t count_and_add(input byte_t driver[]);
    count_and_add = 16 * driver.size();
    foreach (driver[i]) count_and_add += driver[i];
  endfunction
  nettype byte_t sum_t with count_and_add;
  nettype sum_t also_t;

  sum_t a;
  also_t b;
  assign a = 8'd1;
  assign a = 8'd2;
  assign b = 8'd4;
  alias a = b;

  initial begin
    #1 $display("a=%h b=%h", a, b);
    $finish;
  end
endmodule
