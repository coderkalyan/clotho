module top;
  class holder_c;
    int d [];
  endclass
  int f [3];
  holder_c h;
  int aa [string][$];
  initial begin
    f = '{1, 2, 3};
    h = new;
    h.d = f;
    $display("property %0d: %0d %0d %0d", h.d.size(), h.d[0], h.d[1], h.d[2]);
    aa["j"] = '{8};
    aa["k"] = f;
    $display("entry k %0d: %0d %0d %0d", aa["k"].size(), aa["k"][0], aa["k"][1], aa["k"][2]);
    $display("entry j %0d: %0d", aa["j"].size(), aa["j"][0]);
    $finish;
  end
endmodule
