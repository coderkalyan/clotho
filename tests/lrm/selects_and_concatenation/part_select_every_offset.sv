// 11.5.1: an indexed part-select is right at every offset, from wholly below
// the vector to wholly above it, for widths around a machine word, in 4-state
// and 2-state vectors. The counts are of wrong bits. Each bit is compared with
// the formula, not with a stored copy, which could have lost the same x or z.
module sweep #(parameter type T = logic, parameter int N = 1)
              (output int reads, output int writes);
  T [299:0] base, v;
  T [N-1:0] value, part;
  T         want;

  // The pattern does not repeat after 8, 32 or 64 bits, so a select that is off
  // by a byte or a word shows.
  function automatic logic pattern(input int k);
    case ((k * 3 + k / 7) % 11)
      0:          return 1'bx;
      1:          return 1'bz;
      2, 5, 6, 9: return 1'b1;
      default:    return 1'b0;
    endcase
  endfunction

  initial begin
    for (int k = 0; k < 300; k++) base[k] = pattern(k);
    for (int k = 0; k < N; k++) value[k] = pattern(k + 301);
    for (int o = -N; o <= 300; o++) begin
      part = base[o +: N];
      for (int k = 0; k < N; k++) begin
        want = 1'bx;
        if (o + k >= 0 && o + k < 300) want = pattern(o + k);
        if (part[k] !== want) reads = reads + 1;
      end
      v = base;
      v[o +: N] = value;
      for (int k = 0; k < 300; k++) begin
        if (k >= o && k < o + N) want = pattern(k - o + 301);
        else want = pattern(k);
        if (v[k] !== want) writes = writes + 1;
      end
    end
  end
endmodule

module t;
  int r1, r33, r64, r65, r130;
  int w1, w33, w64, w65, w130;
  int br1, br33, br64, br65, br130;
  int bw1, bw33, bw64, bw65, bw130;
  sweep #(.T(logic), .N(1))   s1(.reads(r1), .writes(w1));
  sweep #(.T(logic), .N(33))  s33(.reads(r33), .writes(w33));
  sweep #(.T(logic), .N(64))  s64(.reads(r64), .writes(w64));
  sweep #(.T(logic), .N(65))  s65(.reads(r65), .writes(w65));
  sweep #(.T(logic), .N(130)) s130(.reads(r130), .writes(w130));
  sweep #(.T(bit), .N(1))     b1(.reads(br1), .writes(bw1));
  sweep #(.T(bit), .N(33))    b33(.reads(br33), .writes(bw33));
  sweep #(.T(bit), .N(64))    b64(.reads(br64), .writes(bw64));
  sweep #(.T(bit), .N(65))    b65(.reads(br65), .writes(bw65));
  sweep #(.T(bit), .N(130))   b130(.reads(br130), .writes(bw130));
  initial begin
    #1;
    $display("logic 1 read=%0d write=%0d", r1, w1);
    $display("logic 33 read=%0d write=%0d", r33, w33);
    $display("logic 64 read=%0d write=%0d", r64, w64);
    $display("logic 65 read=%0d write=%0d", r65, w65);
    $display("logic 130 read=%0d write=%0d", r130, w130);
    $display("bit 1 read=%0d write=%0d", br1, bw1);
    $display("bit 33 read=%0d write=%0d", br33, bw33);
    $display("bit 64 read=%0d write=%0d", br64, bw64);
    $display("bit 65 read=%0d write=%0d", br65, bw65);
    $display("bit 130 read=%0d write=%0d", br130, bw130);
  end
endmodule
