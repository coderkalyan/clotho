module top;
  class holder_c;
    int qq [$][$];
  endclass
  holder_c h;
  int aa [int][$];
  int none [$];
  task automatic give(output int o [$], input int v);
    #2 o = '{v, v + 1};
  endtask
  initial begin
    h = new;
    h.qq.push_back(none);
    aa[500] = none;
    fork
      give(h.qq[0], 10);
      give(aa[500], 20);
    join_none
    #1;
    for (int i = 0; i < 100; i++) begin
      h.qq.push_back(none);
      aa[i] = none;
    end
    #2;
    $display("property %0d: %0d: %0d %0d", h.qq.size(), h.qq[0].size(), h.qq[0][0], h.qq[0][1]);
    $display("entry %0d: %0d: %0d %0d", aa.num(), aa[500].size(), aa[500][0], aa[500][1]);
    $finish;
  end
endmodule
