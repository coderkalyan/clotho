// A list in a foreach over an associative array reads what each index selects (18.5.7.1), also
// where indexes differ only above their low 64 bits, or are strings or aggregates (7.8).
module t;
  typedef bit [64:0] wide_t;
  typedef struct {
    int a;
    int b;
  } pair_t;
  typedef int ints_t[2];

  class C;
    rand int w_sum[2], w_in[2], s_sum[2], s_in[2], p_sum[2], a_sum[2], i_sum[2], g_sum[2];
    rand bit [1:0] w_un[2][3], s_un[2][3];
    int w[wide_t];
    int s[string];
    int p[pair_t];
    int a[ints_t];
    int i[int];
    int g[integer];
    int m[2][2] = '{'{1, 2}, '{3, 4}};

    constraint wide {
      foreach (w[k]) w_sum[k[64]] == m[k[64]].sum();
      foreach (w[k]) w_in[k[64]] inside {m[k[64]]};
      foreach (w[k]) unique {w_un[k[64]]};
    }
    constraint text {
      foreach (s[k]) s_sum[s[k]] == m[s[k]].sum();
      foreach (s[k]) s_in[s[k]] inside {m[s[k]]};
      foreach (s[k]) unique {s_un[s[k]]};
    }
    constraint aggregate {
      foreach (p[k]) p_sum[p[k]] == m[p[k]].sum();
      foreach (a[k]) a_sum[a[k]] == m[a[k]].sum();
    }
    // Indexes that fit in 64 bits, whose lists are shared.
    constraint narrow {
      foreach (i[k]) i_sum[i[k]] == m[i[k]].sum();
      foreach (g[k]) g_sum[g[k]] == m[g[k]].sum();
    }
  endclass

  C c;
  int failed, wrong;

  function automatic bit distinct(bit [1:0] r[3]);
    return r[0] != r[1] && r[0] != r[2] && r[1] != r[2];
  endfunction

  initial begin
    c = new;
    c.w[65'h0_0000_0000_0000_0000] = 0;
    c.w[65'h1_0000_0000_0000_0000] = 1;
    c.s["a"] = 0;
    c.s["a string longer than the eight bytes of a word"] = 1;
    c.p['{1, 2}] = 0;
    c.p['{3, 4}] = 1;
    c.a['{1, 2}] = 0;
    c.a['{3, 4}] = 1;
    c.i[-1] = 0;
    c.i[1] = 1;
    c.g[-1] = 0;
    c.g[1] = 1;
    repeat (50) begin
      if (c.randomize() != 1) failed++;
      foreach (c.w_un[r]) begin
        if (!distinct(c.w_un[r]) || !distinct(c.s_un[r])) wrong++;
        if (!(c.w_in[r] inside {c.m[r]}) || !(c.s_in[r] inside {c.m[r]})) wrong++;
      end
    end
    $display("failed: %0d, wrong: %0d", failed, wrong);
    $display("wide %0d %0d", c.w_sum[0], c.w_sum[1]);
    $display("string %0d %0d", c.s_sum[0], c.s_sum[1]);
    $display("struct %0d %0d", c.p_sum[0], c.p_sum[1]);
    $display("array %0d %0d", c.a_sum[0], c.a_sum[1]);
    $display("int %0d %0d", c.i_sum[0], c.i_sum[1]);
    $display("integer %0d %0d", c.g_sum[0], c.g_sum[1]);
  end
endmodule
