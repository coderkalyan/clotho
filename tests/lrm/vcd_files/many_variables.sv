`timescale 1ns/1ns

package vcd;  // reads a VCD file back as one history per variable
  string kind[string];   // variable path -> var_type and size
  string index[string];  // variable path -> index in its reference
  string code[string];   // variable path -> identifier code
  string scope[string];  // scope path -> scope_type
  bit is_event[string];  // identifier code -> whether its value means nothing
  string hist[string];   // identifier code -> its changes, as time in ns:value
  string prior[string];  // identifier code -> hist without the last time
  longint last[string];  // identifier code -> the last time in hist
  bit sections;          // whether hist names the section of a value

  function automatic string rest(int fd);  // the tokens up to $end, joined
    string tok, all;
    while ($fscanf(fd, "%s", tok) == 1 && tok != "$end") all = {all, tok};
    return all;
  endfunction

  function automatic void load(string file);
    string tok, size, id, path, name, section, val;
    longint n, fs, now = -1;
    int fd, i;
    kind.delete();
    fd = $fopen(file, "r");
    if (fd == 0) begin $display("no file %s", file); return; end
    while ($fscanf(fd, "%s", tok) == 1)
      case (tok)
        "$date", "$version", "$comment", "$enddefinitions": void'(rest(fd));
        "$timescale": begin
          val = rest(fd);
          void'($sscanf(val, "%d%s", n, id));
          fs = n * (id == "ns" ? 1000000 : id == "ps" ? 1000 : id == "fs" ? 1 : 0);
        end
        "$scope": begin
          void'($fscanf(fd, "%s", val));
          path = {path, ".", rest(fd)};
          scope[path.substr(1, path.len() - 1)] = val;
        end
        "$upscope": begin
          void'(rest(fd));
          for (i = path.len() - 1; i > 0 && path[i] != "."; i--) ;
          path = path.substr(0, i - 1);
        end
        "$var": begin
          void'($fscanf(fd, "%s%s%s", tok, size, id));
          val = rest(fd);  // the reference
          for (i = 0; i < val.len() && val[i] != "["; i++) ;
          name = {path.substr(1, path.len() - 1), ".", val.substr(0, i - 1)};
          if (kind.exists(name)) $display("%s is defined twice", name);
          is_event[id] = tok == "event";
          if (tok == "realtime") tok = "real";  // synonyms
          if (tok != "real" && tok != "event") tok = {tok, " ", size};
          kind[name] = tok;
          index[name] = val.substr(i, val.len() - 1);
          code[name] = id;
          hist[id] = "";
          prior[id] = "";
          last[id] = -2;
        end
        "$dumpvars", "$dumpall", "$dumpon", "$dumpoff": section = tok;
        "$end": section = "";
        default:
          if (tok[0] == "#") begin
            void'($sscanf(tok, "#%d", n));
            now = n * fs / 1000000;
          end else begin
            if (tok[0] inside {"b", "B", "r", "R"}) begin
              val = tok.substr(1, tok.len() - 1);
              void'($fscanf(fd, "%s", id));
            end else begin
              val = tok.substr(0, 0);
              id = tok.substr(1, tok.len() - 1);
            end
            if (!hist.exists(id)) $display("%s at %0d has no $var", val, now);
            else begin  // of several changes at one time, the last one counts
              if (is_event[id]) val = "-";
              if (last[id] != now) prior[id] = hist[id];
              hist[id] = {prior[id], $sformatf(" %0d:%s", now, val.tolower())};
              if (sections && section != "") hist[id] = {hist[id], "(", section, ")"};
              last[id] = now;
            end
          end
      endcase
    $fclose(fd);
  endfunction

  function automatic void show(string name);
    if (kind.exists(name)) $display("%s %s:%s", name, kind[name], hist[code[name]]);
    else $display("%s is not dumped", name);
  endfunction

  function automatic void show_all();
    foreach (kind[p]) show(p);
  endfunction

  function automatic void show_scope(string path);
    if (scope.exists(path)) $display("%s %s", path, scope[path]);
    else $display("%s is not a scope", path);
  endfunction
endpackage

package check;
  // Counts the variables, their distinct values and the bad characters in codes.
  function automatic void census();
    int bad;
    bit values[string];
    string id;
    foreach (vcd::kind[p]) begin
      id = vcd::code[p];
      values[vcd::hist[id]] = 1;
      for (int i = 0; i < id.len(); i++)
        if (id[i] < 33 || id[i] > 126) bad++;
    end
    $display("variables: %0d", vcd::kind.num());
    $display("distinct values: %0d", values.num());
    $display("characters outside ! to ~: %0d", bad);
  endfunction
endpackage

// More variables than there are one-character identifier codes: each keeps a
// code of its own, of printable characters. The values are 0 to 99.
module t;
  logic [6:0]
    v0 = 0, v1 = 1, v2 = 2, v3 = 3, v4 = 4, v5 = 5, v6 = 6, v7 = 7, v8 = 8, v9 = 9,
    v10 = 10, v11 = 11, v12 = 12, v13 = 13, v14 = 14, v15 = 15, v16 = 16, v17 = 17,
    v18 = 18, v19 = 19, v20 = 20, v21 = 21, v22 = 22, v23 = 23, v24 = 24, v25 = 25,
    v26 = 26, v27 = 27, v28 = 28, v29 = 29, v30 = 30, v31 = 31, v32 = 32, v33 = 33,
    v34 = 34, v35 = 35, v36 = 36, v37 = 37, v38 = 38, v39 = 39, v40 = 40, v41 = 41,
    v42 = 42, v43 = 43, v44 = 44, v45 = 45, v46 = 46, v47 = 47, v48 = 48, v49 = 49,
    v50 = 50, v51 = 51, v52 = 52, v53 = 53, v54 = 54, v55 = 55, v56 = 56, v57 = 57,
    v58 = 58, v59 = 59, v60 = 60, v61 = 61, v62 = 62, v63 = 63, v64 = 64, v65 = 65,
    v66 = 66, v67 = 67, v68 = 68, v69 = 69, v70 = 70, v71 = 71, v72 = 72, v73 = 73,
    v74 = 74, v75 = 75, v76 = 76, v77 = 77, v78 = 78, v79 = 79, v80 = 80, v81 = 81,
    v82 = 82, v83 = 83, v84 = 84, v85 = 85, v86 = 86, v87 = 87, v88 = 88, v89 = 89,
    v90 = 90, v91 = 91, v92 = 92, v93 = 93, v94 = 94, v95 = 95, v96 = 96, v97 = 97,
    v98 = 98, v99 = 99;
  initial begin
    $dumpfile("vcd_files_many_variables.vcd");
    $dumpvars(0, t);
    #5 $dumpflush;
    vcd::load("vcd_files_many_variables.vcd");
    check::census();
  end
endmodule
