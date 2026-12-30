// A state variable gives the position of a slice of a non-random array. Its value at the call
// decides which elements are members, and so whether two members are equal (7.4.5, 18.5.4).
module t;
  class C;
    rand bit [1:0] x;
    bit [1:0] s[4];
    int k;
    constraint u { unique {x, s[k +: 2]}; }
  endclass

  C c;

  function automatic void show(int k);
    bit seen[4];
    int solved = 0;
    c.k = k;
    repeat (200)
      if (c.randomize() == 1) begin
        solved++;
        seen[c.x] = 1;
      end
    $write("k=%0d solved: %0d, x:", k, solved);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  endfunction

  initial begin
    c = new;
    c.s[0] = 0;
    c.s[1] = 1;
    c.s[2] = 1;
    c.s[3] = 2;
    show(0);
    show(1);
    show(2);
  end
endmodule
