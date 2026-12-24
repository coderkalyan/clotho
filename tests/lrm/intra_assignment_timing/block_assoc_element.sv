// An associative array element is allocated when the delay ends, at the key of that time.
module t;
  int aa [int];
  int k = 1, src = 9;
  initial begin
    aa[k] = #5 src;
    $display("done num=%0d key1=%0d key2=%0d", aa.num(), aa.exists(1), aa.exists(2));
    $display("value %0d", aa[2]);
  end
  initial begin
    #2 k = 2;
    src = 8;
    #1 $display("pending num=%0d", aa.num());
  end
endmodule
