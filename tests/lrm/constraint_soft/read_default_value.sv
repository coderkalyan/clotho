// A string read past its end is 0 (Table 6-9): it is neither missing nor an error, in a soft
// constraint and in a hard one.
module t;
  class C;
    rand bit [7:0] x, y, z, w;
    string s = "ab";
    string empty;
    int arr[4] = '{10, 11, 12, 13};
    constraint c {
      soft x == s[2];
      y == s[5];
      soft z == arr[s[5]];
      soft w == empty[0];
    }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d %0d %0d %0d %0d", c.randomize(), c.x, c.y, c.z, c.w);
  end
endmodule
