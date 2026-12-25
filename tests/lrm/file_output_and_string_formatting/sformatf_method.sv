// A string method can be called on the result of $sformatf.
module sformatf_method;
  int n;

  initial begin
    n = 12345;
    $display("%0d", $sformatf("%0d", n).len());
  end
endmodule
