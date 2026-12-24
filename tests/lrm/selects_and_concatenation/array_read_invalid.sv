// 11.5.2, 7.4.5 (Table 7-1): an element read at an invalid address has the value
// the table gives for its type. For a structure that is member by member, and
// a member with an initializer has the value of the initializer.
module t;
  typedef enum logic [1:0] {A = 2'd1, B = 2'd2} four_t;
  typedef enum {C = 1, D = 2} two_t;
  typedef struct {
    int         n = 7;
    logic [3:0] x;
    string      s;
  } rec_t;
  class item;
  endclass

  logic [7:0] m    [0:1] = '{8'hA5, 8'hA5};
  int         n    [0:1] = '{5, 5};
  string      s    [0:1] = '{"a", "b"};
  real        r    [0:1] = '{1.5, 2.5};
  four_t      four [0:1] = '{A, B};
  two_t       two  [0:1] = '{C, D};
  item        h    [0:1];
  logic [3:0] grid [0:1][0:1] = '{'{4'h1, 4'h2}, '{4'h3, 4'h4}};
  rec_t       recs [0:1];
  logic [3:0] row  [0:1];
  rec_t       rec;
  integer     i;

  initial begin
    h[0] = new;
    h[1] = new;
    for (int k = 0; k < 2; k++) begin
      recs[k].n = 1;
      recs[k].x = 4'h0;
      recs[k].s = "c";
    end
    i = -1;
    $display("below %b %0d", m[i], n[i]);
    i = 'x;
    $display("unknown %b %0d", m[i], n[i]);
    i = 2;
    $display("above %b %0d", m[i], n[i]);
    $display("string [%s]", s[i]);
    $display("real %0.1f", r[i]);
    $display("4-state enum %b", four[i]);
    $display("2-state enum %0d", two[i]);
    $display("class is null %b", h[i] == null);
    row = grid[i];
    $display("row %b %b", row[0], row[1]);
    rec = recs[i];
    $display("struct %0d %b [%s]", rec.n, rec.x, rec.s);
  end
endmodule
