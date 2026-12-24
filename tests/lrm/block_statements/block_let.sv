// A let can be declared in both kinds of block.
module m;
  initial begin
    let inc(a) = a + 1;
    $display("%0d", inc(4));
    fork
      let twice(a) = a * 2;
      $display("%0d", twice(4));
    join
  end
endmodule
