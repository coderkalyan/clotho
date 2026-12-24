// 7.8.6: a write with an invalid index is ignored in every form, at any level.
module top;
  typedef logic [3:0] nib_t;
  typedef struct {
    int x, y;
  } st_t;
  int inc[nib_t], add[nib_t], lit[nib_t], zed[nib_t];
  st_t s[nib_t];
  int q[nib_t][$];
  int m[nib_t][nib_t];
  nib_t k, z;
  initial begin
    k = 4'b000x;
    z = 4'b000z;
    inc[0] = 10;
    inc[k]++;
    $display("++ num %0d value %0d", inc.num(), inc[0]);
    add[0] = 10;
    add[k] += 5;
    $display("+= num %0d value %0d", add.num(), add[0]);
    lit[0] = 10;
    lit[4'b000x] = 5;
    $display("literal num %0d value %0d", lit.num(), lit[0]);
    zed[0] = 10;
    zed[z] = 5;
    $display("z num %0d value %0d", zed.num(), zed[0]);
    s[0].x = 10;
    s[k].x = 5;
    $display("member num %0d value %0d", s.num(), s[0].x);
    q[0] = {10};
    q[k].push_back(5);
    $display("method num %0d size %0d", q.num(), q[0].size());
    m[0][0] = 10;
    m[k][0] = 5;
    $display("outer num %0d value %0d", m.num(), m[0][0]);
    m[0][k] = 5;
    $display("inner num %0d value %0d", m[0].num(), m[0][0]);
  end
endmodule
