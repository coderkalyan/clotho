// 7.8.5: a fixed-size array of strings is a legal index type. It is compared string by
// string, and an empty string in it is valid.
module top;
  typedef string names_t[2];
  int n[names_t];
  names_t k;
  initial begin
    k = '{"", "b"};
    n[k] = 3;
    k = '{"b", ""};
    n[k] = 4;
    $display("num %0d", n.num());
    $display("empty last %0d", n[k]);
    k = '{"", "b"};
    $display("empty first %0d", n[k]);
  end
endmodule
