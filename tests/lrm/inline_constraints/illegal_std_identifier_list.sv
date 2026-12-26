// A scope randomize has no identifier list after with.
module t;
  bit [15:0] a;
  initial begin
    $display("%0d", std::randomize(a) with (a) { a == 5; });
  end
endmodule
