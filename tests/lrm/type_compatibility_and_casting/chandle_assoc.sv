// A chandle can index an associative array and be an element of one; null is a valid index.
module top;
  chandle c;
  int count [chandle];
  chandle by_name [string];
  initial begin
    count[c] = 7;
    $display("index %0d %0d", count.num(), count[c]);
    by_name["a"] = c;
    $display("element %0d %b", by_name.num(), by_name["a"] == null);
  end
endmodule
