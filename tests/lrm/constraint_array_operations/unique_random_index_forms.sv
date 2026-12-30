// An element that a random index selects is that variable in a unique group (18.5.4,
// docs/lrm/990.md): beside the whole array, a slice of it, another element or a second
// index, and through two dimensions. Two state operands stay two, so equal positions of a
// state array are excluded (docs/lrm/990.md).
module t;
  class Forms;
    rand bit [1:0] a[3];
    rand bit [2:0] i, j, k;
    constraint c {
      i < 3; j < 3; k < 3;
      unique {a, a[i]};
      unique {a[1:2], a[j]};
      unique {a[k], a[0]};
      unique {this.a[j], a};
    }
  endclass

  class Rows;
    rand bit [2:0] m[2][2];
    rand bit i, j;
    rand bit [2:0] x;
    constraint c { unique {m[i][j], x}; unique {m[i][0], m[j][0]}; }
  endclass

  class State;
    bit [3:0] s[3] = '{1, 2, 3};
    rand bit [1:0] i, j;
    constraint c { unique {s[i], s[j]}; }
  endclass

  Forms f = new;
  Rows r = new;
  State s = new;
  bit failed, wrong;
  bit seen_k[3], same_ij, same_i, same_row;

  initial begin
    repeat (300) begin
      if (!f.randomize() || !r.randomize() || !s.randomize()) failed = 1;
      if (f.a[0] == f.a[1] || f.a[0] == f.a[2] || f.a[1] == f.a[2]) wrong = 1;
      if (r.m[r.i][r.j] == r.x) wrong = 1;
      if (r.i != r.j && r.m[0][0] == r.m[1][0]) wrong = 1;
      if (s.i == s.j) wrong = 1;
      seen_k[f.k] = 1;
      if (r.i == r.j) same_row = 1;
    end
    $display("failed: %0d, wrong: %0d, k: %0d%0d%0d, same row: %0d", failed, wrong,
             seen_k[0], seen_k[1], seen_k[2], same_row);
  end
endmodule
