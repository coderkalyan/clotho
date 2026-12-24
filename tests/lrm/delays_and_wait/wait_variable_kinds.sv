// 9.4.2, 9.4.3: a condition on a variable of any kind is evaluated again when its
// value, an element or its size changes. Each line prints the time of its write.
`timescale 1ns/1ns
module top;
  typedef struct { int a, b; } pair_t;
  string s = "no";
  pair_t r;
  int fixed [3];
  int aa [int];
  int nested [2][$];
  byte stream [$];
  logic [199:0] wide = 0;
  int q [$] = {1};
  int d [];

  initial wait (s == "go") $display("string %0d", $time);
  initial wait (r.a == 5) $display("struct %0d", $time);
  initial wait (fixed[1] == 5) $display("fixed array %0d", $time);
  initial wait (aa.num() == 1) $display("associative array %0d", $time);
  initial wait (nested[0].size() == 1) $display("inner queue %0d", $time);
  initial wait ($bits(stream) > 60) $display("bits of queue %0d", $time);
  initial wait (wide) $display("wide vector %0d", $time);
  initial wait (q.size() == 0) $display("queue delete %0d", $time);
  initial wait (d.size() > 0) $display("dynamic array %0d", $time);

  initial begin
    #1 s = "go";
    #1 r = '{5, 6};
    #1 fixed = '{4, 5, 6};
    #1 aa[3] = 0;
    #1 nested[0].push_back(1);
    #1 repeat (8) stream.push_back(0);
    #1 wide[150] = 1;
    #1 q.delete();
    #1 d = new[3];
  end
endmodule
