// 7.8.5, 7.9.2, 7.9.3: the same as nested_struct_keys for struct indices that hold a
// string, so that the indices differ in length.
module top;
  typedef struct {
    string s;
    int i;
  } key_t;
  int v[key_t][key_t];
  key_t a, b;
  initial begin
    a = '{"a", 1};
    b = '{"bee", 2};
    v[a][a] = 5;
    v[a][b] = 1;
    v[b][a] = 7;
    $display("exists %0d %0d %0d", v[a].exists(b), v[b].exists(a), v[b].exists(b));
    v[a].delete(b);
    $display("deleted exists %0d num %0d", v[a].exists(b), v[a].num());
    $display("others %0d %0d", v[a][a], v[b][a]);
  end
endmodule
