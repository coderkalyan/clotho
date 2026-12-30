// A state variable that is reached twice is one member too, while two state variables with
// equal values are two members and make the call fail. 18.5.4 does not mention repetition, so
// the first part is a ruling on its "group of variables".
module t;
  class C;
    rand bit [1:0] x;
    bit [1:0] s;
    bit [1:0] sa[2];
    int k;
    constraint variable { unique {x, s, s}; }
    constraint element { unique {sa, sa[k]}; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    c.s = 2;
    c.sa[0] = 1;
    c.sa[1] = 3;
    c.k = 1;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");

    c.sa[0] = 3;
    $display("sa[0] equal to sa[1]: %0d", c.randomize());
  end
endmodule
