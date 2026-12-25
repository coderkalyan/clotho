// 35.4, 35.5.3: each instance exports the function under the same linkage name.
module counter #(parameter int STEP = 1);
  int total;
  export "DPI-C" function bump;
  function int bump();
    total = total + STEP;
    return total;
  endfunction
endmodule

module t;
  counter #(2) c1();
  counter #(5) c2();
  initial begin
    $display("c1 %0d", c1.bump());
    $display("c1 %0d", c1.bump());
    $display("c2 %0d", c2.bump());
  end
endmodule
