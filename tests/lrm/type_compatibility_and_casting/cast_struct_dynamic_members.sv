// 6.24.3: two structure types that are not equivalent are cast through the bit stream, where the
// first member of variable size takes the bits that the fixed ones leave and the others are empty.
module top;
  typedef struct { string a; string b; } from_t;
  typedef struct { string c; string d; } to_t;
  typedef struct { from_t inner; int k; } outer_from;
  typedef struct { to_t inner; int k; } outer_to;
  typedef from_t two_from [2];
  typedef to_t two_to [2];

  from_t x = '{"ab", "c"};
  to_t y;
  outer_from ox = '{'{"ab", "c"}, 7};
  outer_to oy;
  two_from ax = '{'{"ab", "c"}, '{"d", "e"}};
  two_to ay;

  initial begin
    y = to_t'(x);
    $display("%p", y);
    $display("%0d", to_t'(x) == y);
    oy = outer_to'(ox);
    $display("%p", oy);
    ay = two_to'(ax);
    $display("%p", ay);
  end
endmodule
