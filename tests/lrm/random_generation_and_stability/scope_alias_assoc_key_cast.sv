// An index is cast to the index type (7.8.4). As a byte, 255 is -1 and 259 is 3,
// so aa[255] is the argument aa[-1] and aa[259] is the state variable aa[3].
module assoc_key_cast;
  int aa[byte];
  int k;
  int ok;

  task automatic try_key(int key);
    k = key;
    aa[-1] = 25;
    aa[3] = 30;
    ok = std::randomize(aa[-1]) with {
      aa[-1] inside {[0:50]};
      aa[-1] + aa[k] == 40;
    };
    $display("k=%0d ok=%0d num=%0d aa[-1]=%0d aa[3]=%0d", k, ok, aa.num(),
             aa[-1], aa[3]);
  endtask

  initial begin
    try_key(255);
    try_key(259);
  end
endmodule
