// With a string index the index locators return strings, in lexical order (7.12.1, 7.8.2).
module top;
  int aa[string];
  string k[$];
  initial begin
    aa["mia"] = 30;
    aa["zed"] = 50;
    aa["bo"] = 40;
    aa["al"] = 5;
    k = aa.find_first_index(x) with (x > 9);
    $display("first_index %s", k[0]);
    k = aa.find_last_index(x) with (x > 9);
    $display("last_index %s", k[0]);
    k = aa.find_index(x) with (x == 5);
    $display("index %s", k[0]);
  end
endmodule
